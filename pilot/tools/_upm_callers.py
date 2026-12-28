interesting=["temperature","box","heat","framework","front","senser"]
count=0
for line in open("/tmp/upm_reloc.txt"):
    if "CALL26" in line and any(k in line for k in interesting):
        print(line.strip())
        count+=1
        if count>80: break
